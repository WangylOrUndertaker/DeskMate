#include "features/feishu/FeishuExtension.h"
#include "integration/FeishuConnector.h"
#include "integration/FeishuCapabilities.h"
#include "integration/FeishuOAuthBackend.h"
#include "integration/ICredentialStore.h"

#include <QJsonDocument>
#include <QJsonArray>
#include <QDate>
#include <QDateTime>
#include <QVariantMap>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

namespace DeskMate {

FeishuExtension::FeishuExtension(FeishuConnector *connector,
                                 ICredentialStore *creds,
                                 QObject *parent)
    : QObject(parent)
    , m_connector(connector)
    , m_creds(creds)
{
}

FeishuOAuthBackend *FeishuExtension::backend() const
{
    if (!m_connector)
        return nullptr;
    // 测试会注入假后端，此时返回 nullptr——所有依赖真实后端的操作
    // （填凭证、发起授权）都应视为"不可用"，而不是崩溃。
    return dynamic_cast<FeishuOAuthBackend *>(m_connector->backend());
}

FeishuExtension::~FeishuExtension()
{
    setEnabled(false);
}

FeatureManifest FeishuExtension::manifest() const
{
    FeatureManifest m;
    m.id = QStringLiteral("feishu");
    m.name = QStringLiteral("飞书连接");
    m.version = QStringLiteral("0.2.0");
    m.apiVersion = 1;
    return m;
}

void FeishuExtension::initialize()
{
    if (m_initialized)
        return;
    m_initialized = true;
    loadConnectedStamp();
    if (m_connector) {
        connect(m_connector, &FeishuConnector::stateChanged,
                this, [this](ConnectorState s) {
                    // 连上就记一笔时间，供设置页显示"上次连接成功 …"。
                    if (s == ConnectorState::Connected)
                        saveConnectedStamp();
                    refreshStateText();
                    emit stateChanged();
                });
        connect(m_connector, &FeishuConnector::errorChanged,
                this, &FeishuExtension::errorChanged);
    }
    // 授权结果从后端透传到 UI（QML 只认本扩展，不直接碰后端）
    if (auto *b = backend()) {
        connect(b, &FeishuOAuthBackend::authorizationFinished, this,
                [this](bool ok, const QString &msg) {
                    m_authorizing = false;
                    // 失败原因必须落到 lastError——否则界面上什么都看不到，
                    // 用户只知道"点了没反应"（实测踩过：回调失败但 lastError 为空）。
                    if (!ok)
                        m_lastAuthError = msg;
                    else
                        m_lastAuthError.clear();
                    emit errorChanged();
                    emit authorizationChanged();
                    if (ok)
                        connectFeishu();      // 授权成功顺手真实探测一次，确认真的能用
                    emit authorizationFinished(ok, msg);
                });
        connect(b, &FeishuOAuthBackend::authUrlReady,
                this, &FeishuExtension::authUrlReady);
    }
    refreshStateText();
}

// ---- 跨重启保持连接（T-243）----

QString FeishuExtension::sessionStampPath()
{
    return QDir::homePath() + QStringLiteral("/.workbuddy/feishu-session.json");
}

void FeishuExtension::loadConnectedStamp()
{
    QFile f(sessionStampPath());
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    m_lastConnectedAt = o.value(QStringLiteral("lastConnectedAt")).toString();
}

void FeishuExtension::saveConnectedStamp()
{
    m_lastConnectedAt = QDateTime::currentDateTime().toString(Qt::ISODate);
    // 只存一个时间戳，不含 token / 用户信息——token 在凭据管理器里，不重复存。
    QJsonObject o;
    o.insert(QStringLiteral("lastConnectedAt"), m_lastConnectedAt);

    const QString path = sessionStampPath();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly))
        return;
    out.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    out.commit();
}

void FeishuExtension::restoreSessionOnStartup()
{
    // 只在"本地确实有 token"时才探。没 token 就是真没授权过，
    // 探了也只是拿到一条失败原因，没必要在启动时多制造一次网络请求。
    auto *b = backend();
    if (!b || !b->hasToken())
        return;

    // 静默探测。为什么不能直接复用 connectFeishu() 的副作用：
    // 它会把失败原因写进 connector 的 lastError 并发 errorChanged，
    // 启动阶段没网 / token 被撤销时，用户一开程序就被红字糊一脸。
    // 这种失败应当表现为"未连接"，具体原因等用户点「重新检查连接」再给。
    const QString prevError = m_lastAuthError;
    connectFeishu();
    if (!isConnected()) {
        if (m_connector)
            m_connector->disconnect();
        m_lastAuthError = prevError;
        emit errorChanged();
    }
    refreshStateText();
    emit stateChanged();
}

QString FeishuExtension::checkConnection()
{
    // 与 restoreSessionOnStartup 的区别：这是**用户主动点的**，
    // 所以他就是在问"到底通不通"，失败原因必须如实给出。
    if (!m_connector)
        return QStringLiteral("飞书扩展未就绪");
    if (!appCredentialsReady())
        return QStringLiteral("还没填 App ID / App Secret");
    auto *b = backend();
    if (b && !b->hasToken())
        return QStringLiteral("还没授权。点「连接飞书」按提示同意一次即可");

    connectFeishu();
    if (isConnected()) {
        const QString who = authorizedUser();
        return who.isEmpty() ? QStringLiteral("连接正常")
                             : QStringLiteral("连接正常（%1）").arg(who);
    }
    const QString err = lastError();
    return err.isEmpty() ? QStringLiteral("连接失败，原因未知") : err;
}

void FeishuExtension::setEnabled(bool enabled)
{
    m_enabled = enabled;
}

void FeishuExtension::shutdown()
{
    if (m_connector)
        disconnect(m_connector, nullptr, this, nullptr);
    // m_connector 由组合根持有，本类不拥有，只解除引用
    m_connector = nullptr;
    m_creds = nullptr;
}

// ---- App 凭证 ----

QString FeishuExtension::appId() const
{
    auto *b = backend();
    return b ? b->appId() : QString();
}

void FeishuExtension::setAppId(const QString &id)
{
    auto *b = backend();
    if (!b)
        return;
    b->setAppCredentials(id, QString());   // 只改 ID 时不动 secret
    emit appCredentialsChanged();
}

void FeishuExtension::saveAppCredentials(const QString &appId, const QString &appSecret)
{
    auto *b = backend();
    if (!b) {
        emit authorizationFinished(false, QStringLiteral("飞书后端未就绪"));
        return;
    }
    b->setAppCredentials(appId, appSecret);
    emit appCredentialsChanged();
    refreshStateText();
    emit stateChanged();
}

void FeishuExtension::clearAppCredentials()
{
    auto *b = backend();
    if (!b) {
        emit authorizationFinished(false, QStringLiteral("飞书后端未就绪"));
        return;
    }
    b->clearAppCredentials();
    m_lastAuthError.clear();
    emit appCredentialsChanged();
    refreshStateText();
    emit stateChanged();
}

bool FeishuExtension::appCredentialsReady() const
{
    auto *b = backend();
    return b && b->hasAppCredentials();
}

// ---- 授权 ----

bool FeishuExtension::startAuthorization()
{
    auto *b = backend();
    if (!b) {
        emit authorizationFinished(false, QStringLiteral("飞书后端未就绪"));
        return false;
    }
    QString err;
    if (!b->startAuthorization(&err)) {
        m_lastAuthError = err.isEmpty() ? QStringLiteral("发起授权失败") : err;
        emit errorChanged();
        emit authorizationFinished(false, m_lastAuthError);
        return false;
    }
    m_authorizing = true;
    emit authorizationChanged();
    return true;
}

void FeishuExtension::cancelAuthorization()
{
    auto *b = backend();
    if (b)
        b->cancelAuthorization();
    m_authorizing = false;
    emit authorizationChanged();
}

void FeishuExtension::connectFeishu()
{
    if (m_connector)
        m_connector->connect();
}

void FeishuExtension::disconnectFeishu()
{
    // 断开有两层含义：状态回到 Disconnected + 清掉本地 token。
    // 用户说"断开"就是不希望再拿他的身份查数据，token 必须一起清掉。
    if (m_connector)
        m_connector->disconnect();
    auto *b = backend();
    if (b)
        b->signOut();
    refreshStateText();
    emit stateChanged();
}

// ---- 状态 ----

// ---- 授权快照 / 还原（T-249）----

QString FeishuExtension::exportAuthState() const
{
    auto *b = backend();
    return b ? b->exportAuthState() : QString();
}

bool FeishuExtension::importAuthState(const QString &snapshot)
{
    auto *b = backend();
    if (!b)
        return false;
    if (!b->importAuthState(snapshot))
        return false;
    // 授权回来了，状态也要跟着回来：否则界面上仍是"未连接"，
    // 直到下次重启才恢复——那等于把问题从"要重新授权"变成"要重启"。
    if (b->hasToken()) {
        if (m_connector)
            m_connector->disconnect();
        m_lastAuthError.clear();
        emit errorChanged();
    }
    refreshStateText();
    emit stateChanged();
    return true;
}

void FeishuExtension::refreshStateText()
{
    if (!m_connector) {
        m_stateText = QStringLiteral("未就绪");
        return;
    }
    switch (m_connector->state()) {
    case ConnectorState::Disconnected: m_stateText = QStringLiteral("未连接"); break;
    case ConnectorState::Connecting:   m_stateText = QStringLiteral("连接中…"); break;
    case ConnectorState::Connected:    m_stateText = QStringLiteral("已连接"); break;
    case ConnectorState::Error:        m_stateText = QStringLiteral("连接失败"); break;
    }
}

QString FeishuExtension::stateText() const { return m_stateText; }

bool FeishuExtension::isConnected() const
{
    return m_connector && m_connector->state() == ConnectorState::Connected;
}

bool FeishuExtension::isConnecting() const
{
    return m_connector && m_connector->state() == ConnectorState::Connecting;
}

bool FeishuExtension::isAuthorizing() const { return m_authorizing; }

QString FeishuExtension::lastError() const
{
    // 授权失败的原因优先展示：那是用户刚操作完最需要看到的
    if (!m_lastAuthError.isEmpty())
        return m_lastAuthError;
    return m_connector ? m_connector->lastError() : QString();
}

QString FeishuExtension::backendName() const
{
    return m_connector ? m_connector->backendDisplayName() : QString();
}

QString FeishuExtension::redirectUriHint() const
{
    return FeishuOAuthBackend::redirectUriHint();
}

QString FeishuExtension::authorizedUser() const
{
    auto *b = backend();
    return b ? b->userName() : QString();
}

QVariantList FeishuExtension::capabilityList() const
{
    QVariantList list;
    for (const FeishuCapability &c : feishuCapabilities()) {
        QVariantMap item;
        item.insert(QStringLiteral("id"), c.id);
        item.insert(QStringLiteral("name"), c.displayName);
        item.insert(QStringLiteral("description"), c.description);
        item.insert(QStringLiteral("scopes"), c.scopes.join(QStringLiteral(", ")));
        list.append(item);
    }
    return list;
}

QVariantMap FeishuExtension::queryCapability(const QString &capability,
                                             const QString &fromDate,
                                             const QString &toDate)
{
    QVariantMap out;
    if (!m_connector) {
        out.insert(QStringLiteral("ok"), false);
        out.insert(QStringLiteral("error"), QStringLiteral("飞书扩展未就绪"));
        return out;
    }

    QJsonObject params;
    if (!fromDate.trimmed().isEmpty())
        params.insert(QStringLiteral("from"), fromDate.trimmed());
    if (!toDate.trimmed().isEmpty())
        params.insert(QStringLiteral("to"), toDate.trimmed());

    QJsonValue data;
    QString err;
    if (!m_connector->query(capability, params, &data, &err)) {
        out.insert(QStringLiteral("ok"), false);
        out.insert(QStringLiteral("error"), err);
        if (err.contains(QStringLiteral("权限"))) {
            const FeishuCapability *c = findFeishuCapability(capability);
            if (c)
                out.insert(QStringLiteral("hint"), m_connector->authHint(c->scopes));
        }
        return out;
    }

    out.insert(QStringLiteral("ok"), true);
    if (data.isObject())
        out.insert(QStringLiteral("data"), QString::fromUtf8(
            QJsonDocument(data.toObject()).toJson(QJsonDocument::Compact)));
    else if (data.isArray())
        out.insert(QStringLiteral("data"), QString::fromUtf8(
            QJsonDocument(data.toArray()).toJson(QJsonDocument::Compact)));
    else
        out.insert(QStringLiteral("data"), data.toVariant().toString());
    return out;
}

// ---- 对话入口 ----

QString FeishuExtension::matchIntent(const QString &text)
{
    return matchFeishuIntent(text);
}

bool FeishuExtension::isStatusQuery(const QString &text)
{
    return isFeishuStatusQuery(text);
}

QString FeishuExtension::describeStatus()
{
    // "你连上飞书了吗"这类问题的答案必须由程序如实给出（T-243）。
    // 不能让模型去猜：它不知道DeskMate到底连没连上，会编出一句
    // "我本身不支持接入飞书，请打开飞书 App 去打卡"——用户照做了，问题还在。
    if (!appCredentialsReady())
        return QStringLiteral(
            "飞书还没配置。请到右键菜单「查看功能」→「飞书办公」填 App ID 和 App Secret，"
            "然后点「连接飞书」按提示同意一次。");

    auto *b = backend();
    const bool hasTok = b && b->hasToken();
    if (!hasTok)
        return QStringLiteral(
            "App 凭证已填好，但还没完成授权。请到右键菜单「查看功能」→「飞书办公」点「连接飞书」，"
            "在弹出的浏览器里同意授权。");

    if (isConnected()) {
        const QString who = authorizedUser();
        const QString at = m_lastConnectedAt.isEmpty()
                               ? QString()
                               : QStringLiteral("（连接时间 %1）")
                                     .arg(m_lastConnectedAt.replace(QLatin1Char('T'),
                                                                    QLatin1Char(' ')).left(16));
        if (who.isEmpty())
            return QStringLiteral("飞书已连接，可以正常查询考勤、待办和日历%1。").arg(at);
        return QStringLiteral("飞书已连接，当前授权用户是 %1%2，可以直接问我考勤、待办或日程。")
            .arg(who, at);
    }

    // 有 token 但没连上：说明 token 失效了（过期 / 被撤销 / 应用停用）
    const QString err = lastError();
    if (err.isEmpty())
        return QStringLiteral(
            "飞书授权信息在，但现在连不上（可能是网络或授权已失效）。"
            "请到右键菜单「查看功能」→「飞书办公」点「连接飞书」重新授权一次。");
    return QStringLiteral("飞书现在连不上：%1\n请到右键菜单「查看功能」→「飞书办公」重新连接。").arg(err);
}

bool FeishuExtension::parseDateRange(const QString &text, QString *fromIso, QString *toIso)
{
    const QDate today = QDate::currentDate();
    // 周一为一周起点（国内习惯），Qt 的 dayOfWeek：周一=1
    const int dow = today.dayOfWeek();
    const QDate thisMonday = today.addDays(-(dow - 1));

    if (text.contains(QStringLiteral("上周")) || text.contains(QStringLiteral("上个星期"))) {
        *fromIso = thisMonday.addDays(-7).toString(Qt::ISODate);
        *toIso = thisMonday.addDays(-1).toString(Qt::ISODate);
        return true;
    }
    if (text.contains(QStringLiteral("本周")) || text.contains(QStringLiteral("这周"))
        || text.contains(QStringLiteral("这星期")) || text.contains(QStringLiteral("这个星期"))) {
        *fromIso = thisMonday.toString(Qt::ISODate);
        *toIso = today.toString(Qt::ISODate);
        return true;
    }
    if (text.contains(QStringLiteral("上个月")) || text.contains(QStringLiteral("上月"))) {
        const QDate firstOfThisMonth(today.year(), today.month(), 1);
        const QDate lastOfPrev = firstOfThisMonth.addDays(-1);
        *fromIso = QDate(lastOfPrev.year(), lastOfPrev.month(), 1).toString(Qt::ISODate);
        *toIso = lastOfPrev.toString(Qt::ISODate);
        return true;
    }
    if (text.contains(QStringLiteral("这个月")) || text.contains(QStringLiteral("本月"))) {
        *fromIso = QDate(today.year(), today.month(), 1).toString(Qt::ISODate);
        *toIso = today.toString(Qt::ISODate);
        return true;
    }
    if (text.contains(QStringLiteral("今天"))) {
        *fromIso = today.toString(Qt::ISODate);
        *toIso = today.toString(Qt::ISODate);
        return true;
    }
    if (text.contains(QStringLiteral("昨天"))) {
        const QDate y = today.addDays(-1);
        *fromIso = y.toString(Qt::ISODate);
        *toIso = y.toString(Qt::ISODate);
        return true;
    }
    return false;
}

bool FeishuExtension::runIntent(const QString &capabilityId,
                                const QString &userText,
                                QString *dataTextOut,
                                QString *errorOut)
{
    if (!m_connector) {
        if (errorOut)
            *errorOut = QStringLiteral("飞书扩展未就绪");
        return false;
    }
    // 未连接时给引导，而不是让用户看到"没有数据"
    if (!isConnected()) {
        if (errorOut) {
            // 分清两种"没连上"：没填凭证 vs 填了但没授权
            if (!appCredentialsReady()) {
                *errorOut = QStringLiteral(
                    "还没连接飞书。请到右键菜单「查看功能」→「飞书办公」，填入飞书应用的 App ID 和 App Secret，"
                    "然后点「连接飞书」按提示授权一次。");
            } else {
                *errorOut = QStringLiteral(
                    "飞书还没授权。请到右键菜单「查看功能」→「飞书办公」点「连接飞书」，"
                    "在弹出的浏览器里同意授权。");
            }
        }
        return false;
    }

    QJsonObject params;
    QString from, to;
    if (parseDateRange(userText, &from, &to)) {
        params.insert(QStringLiteral("from"), from);
        params.insert(QStringLiteral("to"), to);
    } else {
        // 没说话日期：默认查最近 7 天——用户说"查打卡"就是想看最近的
        const QDate today = QDate::currentDate();
        params.insert(QStringLiteral("from"), today.addDays(-6).toString(Qt::ISODate));
        params.insert(QStringLiteral("to"), today.toString(Qt::ISODate));
    }

    QJsonValue data;
    QString err;
    if (!m_connector->query(capabilityId, params, &data, &err)) {
        if (errorOut) {
            *errorOut = err;
            const FeishuCapability *c = findFeishuCapability(capabilityId);
            if (c && err.contains(QStringLiteral("权限"))) {
                const QString hint = m_connector->authHint(c->scopes);
                if (!hint.isEmpty())
                    *errorOut = err + QStringLiteral("\n") + hint;
            }
        }
        return false;
    }

    if (dataTextOut) {
        if (data.isObject())
            *dataTextOut = QString::fromUtf8(
                QJsonDocument(data.toObject()).toJson(QJsonDocument::Compact));
        else if (data.isArray())
            *dataTextOut = QString::fromUtf8(
                QJsonDocument(data.toArray()).toJson(QJsonDocument::Compact));
        else
            *dataTextOut = data.toVariant().toString();
    }
    return true;
}

} // namespace DeskMate
