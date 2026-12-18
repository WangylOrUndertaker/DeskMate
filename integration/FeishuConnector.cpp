#include "integration/FeishuConnector.h"
#include "interfaces/TextCatalog.h"
#include "integration/IFeishuBackend.h"
#include "integration/FeishuCapabilities.h"

#include <QMutexLocker>

namespace DeskMate {

FeishuConnector::FeishuConnector(QObject *parent)
    : QObject(parent)
{
    // D-33：这里**故意不创建默认后端**。真实后端需要 ICredentialStore 与 IHttpClient，
    // 二者由 app 层装配并注入（见 main.cpp）。没有注入时 m_backend 为空，
    // connect() 会明确报"飞书后端未初始化"——而不是偷偷去借外部 CLI 把问题藏起来。
}

FeishuConnector::FeishuConnector(std::unique_ptr<IFeishuBackend> backend, QObject *parent)
    : QObject(parent)
    , m_backend(std::move(backend))
{
}

FeishuConnector::~FeishuConnector() = default;

ConnectorState FeishuConnector::state() const
{
    QMutexLocker lk(&m_mutex);   // D-110
    return m_state;
}

QString FeishuConnector::lastError() const
{
    QMutexLocker lk(&m_mutex);   // D-110
    return m_lastError;
}

void FeishuConnector::setState(ConnectorState s, const QString &err)
{
    QMutexLocker lk(&m_mutex);   // D-110
    const bool stateDiff = (m_state != s);
    const bool errDiff = (m_lastError != err);
    m_state = s;
    m_lastError = err;
    if (stateDiff)
        emit stateChanged(m_state);
    if (errDiff)
        emit errorChanged();
}

void FeishuConnector::connect()
{
    // 先置 Connecting 再探测：探测是同步阻塞的（子进程 ~1.3s），
    // 若不在探测前置状态，用户点按钮后会看到"未连接"卡住一会儿再跳变。
    setState(ConnectorState::Connecting, QString());

    if (!m_backend) {
        setState(ConnectorState::Error, Text::Feishu::kBackendNotInit);
        return;
    }
    if (!m_backend->available()) {
        setState(ConnectorState::Error, m_backend->unavailableReason());
        return;
    }

    QString err;
    if (!m_backend->probe(&err)) {
        // 探测失败：保留后端给的中文原因（已含"缺哪个权限"等可操作信息）
        setState(ConnectorState::Error,
                 err.isEmpty() ? Text::Feishu::kConnFailUnknown2 : err);
        return;
    }
    setState(ConnectorState::Connected, QString());
}

void FeishuConnector::disconnect()
{
    // 契约要求：调用后 state() 必须为 Disconnected（同步）
    setState(ConnectorState::Disconnected, QString());
}

QStringList FeishuConnector::capabilities() const
{
    QStringList ids;
    for (const FeishuCapability &c : feishuCapabilities())
        ids << c.id;
    return ids;
}

bool FeishuConnector::query(const QString &capability,
                            const QJsonObject &params,
                            QJsonValue *data,
                            QString *errorOut)
{
    // D-110：状态判断加锁快照；backend->call 是网络调用（最长 25s），**不持锁执行**
    // （否则 GUI 连接/断开会被阻塞整个查询时长）。错误回写用 setState 走锁。
    ConnectorState st;
    {
        QMutexLocker lk(&m_mutex);
        st = m_state;
    }
    // 未连接必须拒绝。理由：空结果是合法业务状态（那天没打卡），
    // 若用空结果表示"没连上"，用户无法区分"没数据"与"没连通"。
    if (st != ConnectorState::Connected) {
        const QString msg = QStringLiteral(
            "还没连上飞书。请到设置页「飞书连接」保存 App ID / App Secret，"
            "再点「连接飞书（去授权）」按提示同意一次。");
        QMutexLocker lk(&m_mutex);
        m_lastError = msg;
        emit errorChanged();
        if (errorOut)
            *errorOut = msg;
        return false;
    }
    if (!findFeishuCapability(capability)) {
        const QString msg = Text::Feishu::kUnsupportedCap.arg(capability);
        QMutexLocker lk(&m_mutex);
        m_lastError = msg;
        emit errorChanged();
        if (errorOut)
            *errorOut = msg;
        return false;
    }

    QString err;
    if (!m_backend->call(capability, params, data, &err)) {
        QMutexLocker lk(&m_mutex);
        m_lastError = err.isEmpty() ? Text::Feishu::kQueryFail : err;
        emit errorChanged();
        if (errorOut)
            *errorOut = m_lastError;
        return false;
    }

    // 查询成功：清空上次错误，避免界面残留红色提示
    QMutexLocker lk(&m_mutex);
    if (!m_lastError.isEmpty()) {
        m_lastError.clear();
        emit errorChanged();
    }
    return true;
}

QString FeishuConnector::backendId() const
{
    return m_backend ? m_backend->id() : QString();
}

QString FeishuConnector::backendDisplayName() const
{
    return m_backend ? m_backend->displayName() : QString();
}

bool FeishuConnector::backendAvailable() const
{
    return m_backend && m_backend->available();
}

QString FeishuConnector::authHint(const QStringList &missingScopes) const
{
    return m_backend ? m_backend->authHint(missingScopes) : QString();
}

void FeishuConnector::forceStateForTest(ConnectorState s, const QString &err)
{
    setState(s, err);
}

} // namespace DeskMate
