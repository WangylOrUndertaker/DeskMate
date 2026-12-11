#include "features/feishu/FeishuExtension.h"
#include "integration/FeishuConnector.h"
#include "integration/FeishuCapabilities.h"
#include "integration/ICredentialStore.h"

#include <QJsonDocument>
#include <QJsonArray>
#include <QDate>
#include <QDateTime>
#include <QVariantMap>

namespace SpiritPet {

FeishuExtension::FeishuExtension(FeishuConnector *connector,
                                 ICredentialStore *creds,
                                 QObject *parent)
    : QObject(parent)
    , m_connector(connector)
    , m_creds(creds)
    , m_employeeNo(QStringLiteral("C2503003"))
{
}

FeishuExtension::~FeishuExtension()
{
    // shutdown() 已由 ExtensionManager 在 connect 对象销毁前调用
    setEnabled(false);
}

FeatureManifest FeishuExtension::manifest() const
{
    FeatureManifest m;
    m.id = QStringLiteral("feishu");
    m.name = QStringLiteral("飞书连接");
    m.version = QStringLiteral("0.1.0");
    m.apiVersion = 1;
    return m;
}

void FeishuExtension::initialize()
{
    if (m_initialized)
        return;
    m_initialized = true;
    if (m_connector) {
        connect(m_connector, &FeishuConnector::stateChanged,
                this, [this](ConnectorState) { refreshStateText(); emit stateChanged(); });
        connect(m_connector, &FeishuConnector::errorChanged,
                this, &FeishuExtension::errorChanged);
    }
    refreshStateText();
}

void FeishuExtension::setEnabled(bool enabled)
{
    m_enabled = enabled;
}

void FeishuExtension::shutdown()
{
    if (m_connector)
        disconnect(m_connector, nullptr, this, nullptr);
    // m_connector 由组合根持有（PetApplication），本类不拥有，只解除引用
    m_connector = nullptr;
    m_creds = nullptr;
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

void FeishuExtension::connectFeishu()
{
    if (m_connector)
        m_connector->connect();
}

void FeishuExtension::disconnectFeishu()
{
    if (m_connector)
        m_connector->disconnect();
}

QString FeishuExtension::stateText() const
{
    return m_stateText;
}

QString FeishuExtension::lastError() const
{
    return m_connector ? m_connector->lastError() : QString();
}

bool FeishuExtension::isConnected() const
{
    return m_connector && m_connector->state() == ConnectorState::Connected;
}

bool FeishuExtension::isConnecting() const
{
    return m_connector && m_connector->state() == ConnectorState::Connecting;
}

QString FeishuExtension::backendName() const
{
    return m_connector ? m_connector->backendDisplayName() : QString();
}

void FeishuExtension::setEmployeeNo(const QString &no)
{
    const QString t = no.trimmed();
    if (m_employeeNo == t)
        return;
    m_employeeNo = t;
    emit employeeNoChanged();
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
    params.insert(QStringLiteral("employeeNo"), m_employeeNo);

    QJsonValue data;
    QString err;
    if (!m_connector->query(capability, params, &data, &err)) {
        out.insert(QStringLiteral("ok"), false);
        out.insert(QStringLiteral("error"), err);
        // 未授权时附带授权指引，用户能照着做
        if (err.contains(QStringLiteral("权限"))) {
            const FeishuCapability *c = findFeishuCapability(capability);
            if (c)
                out.insert(QStringLiteral("hint"), m_connector->authHint(c->scopes));
        }
        return out;
    }

    out.insert(QStringLiteral("ok"), true);
    // data 可能是对象或数组：统一转成紧凑 JSON 文本，QML 侧按文本展示，
    // 对话侧再交给模型——避免在 C++ 里对每种能力的结构做假设。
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
        if (errorOut)
            *errorOut = QStringLiteral(
                "还没连上飞书。你可以在设置页点「连接飞书」，或者直接对我说\"连一下飞书\"。");
        return false;
    }

    QJsonObject params;
    params.insert(QStringLiteral("employeeNo"), m_employeeNo);
    QString from, to;
    if (parseDateRange(userText, &from, &to)) {
        params.insert(QStringLiteral("from"), from);
        params.insert(QStringLiteral("to"), to);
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
                    *errorOut = err + QStringLiteral("\n授权命令：") + hint;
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

} // namespace SpiritPet
