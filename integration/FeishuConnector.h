#ifndef FEISHUCONNECTOR_H
#define FEISHUCONNECTOR_H

#include "integration/IConnector.h"
#include "integration/IFeishuBackend.h"

#include <QObject>
#include <QJsonObject>
#include <QJsonValue>
#include <QMutex>
#include <memory>

namespace DeskMate {

// 飞书连接器（REQ-232）。实现既有 IConnector 契约，不另造一套生命周期。
//
// 状态机：Disconnected → Connecting → Connected / Error
//   · connect() 做一次真实探测（不是读本地标志），探测通过才算 Connected
//   · 探测失败转 Error 并保留中文原因，用户可看原因、可重试
//   · disconnect() 同步回到 Disconnected，之后 query() 必须被拒
//
// 后端可替换：生产环境由 app 层注入 FeishuOAuthBackend（DeskMate自己完成授权）；
// 测试注入假后端，即可在无网络、无授权的环境断言全部状态（E19 即如此）。
class FeishuConnector : public QObject, public IConnector
{
    Q_OBJECT
public:
    // D-33：默认构造**不再自动创建后端**——后端必须由调用方注入。
    // 原因：创建真实后端需要 ICredentialStore / IHttpClient，而这两者属于 app 层装配；
    // 若在 integration 内部 new 一个，等于把"用哪个后端"的决定权藏进构造函数里。
    explicit FeishuConnector(QObject *parent = nullptr);
    // 注入后端（生产与测试都走这条）；所有权转移给本对象。
    explicit FeishuConnector(std::unique_ptr<IFeishuBackend> backend, QObject *parent = nullptr);
    ~FeishuConnector() override;

    // ---- IConnector ----
    QString id() const override { return QStringLiteral("feishu"); }
    ConnectorState state() const override;   // D-110：加锁读（worker 查询 vs GUI 连接）
    void connect() override;
    void disconnect() override;
    QStringList capabilities() const override;

    // ---- 查询 ----
    // 按能力 id 调用；成功写入 data 并返回 true。
    // 未连接时直接拒绝（不得返回空数据冒充"没有数据"——那会让用户以为真的没有）。
    bool query(const QString &capability,
               const QJsonObject &params,
               QJsonValue *data,
               QString *errorOut);

    // 最近一次失败原因（中文，可直接展示）
    QString lastError() const;   // D-110：加锁读

    // 后端信息（设置页如实展示"当前通过什么方式连接"）
    QString backendId() const;
    QString backendDisplayName() const;
    bool backendAvailable() const;

    // 当前后端给出的授权指引（未授权时非空）
    QString authHint(const QStringList &missingScopes) const;

    // 后端原始指针（不转移所有权）。飞书扩展需要它来做授权、填 App 凭证；
    // 测试注入假后端时，dynamic_cast 到具体类型会返回 nullptr，扩展需容忍。
    IFeishuBackend *backend() const { return m_backend.get(); }

    // 测试注入：不调真实后端，直接把状态置为指定值（供断言构造前置态）
    void forceStateForTest(ConnectorState s, const QString &err = QString());

signals:
    void stateChanged(DeskMate::ConnectorState state);
    void errorChanged();

private:
    void setState(ConnectorState s, const QString &err);

    std::unique_ptr<IFeishuBackend> m_backend;
    ConnectorState m_state = ConnectorState::Disconnected;
    QString m_lastError;
    // D-110：保护 m_state/m_lastError。worker 线程 query() 读状态与 GUI 线程
    // connect()/disconnect() 写状态并发。递归锁（query 内 setState→emit 嵌套）。
    mutable QMutex m_mutex{QMutex::Recursive};
};

} // namespace DeskMate

Q_DECLARE_METATYPE(DeskMate::ConnectorState)

#endif // FEISHUCONNECTOR_H
