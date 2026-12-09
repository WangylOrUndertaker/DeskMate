#ifndef MOCKCONNECTOR_H
#define MOCKCONNECTOR_H

#include <QObject>
#include "integration/IConnector.h"

namespace SpiritPet {

// 示例连接器：演示集成层接入方式，并作为 --selftest 的验证对象。
// 它不连接任何真实系统；connect() 后立即进入 Connected 状态，
// disconnect() 回到 Disconnected。真实连接器（如 FeishuConnector）按同样模式实现，
// 通过 IHttpClient / ICredentialStore 完成实际工作。
class MockConnector : public QObject, public IConnector
{
    Q_OBJECT
public:
    explicit MockConnector(QObject *parent = nullptr);
    ~MockConnector() override = default;

    QString id() const override { return QStringLiteral("mock"); }
    ConnectorState state() const override { return m_state; }
    void connect() override;
    void disconnect() override;
    QStringList capabilities() const override { return {QStringLiteral("echo")}; }

signals:
    void stateChanged(ConnectorState state);

private:
    ConnectorState m_state = ConnectorState::Disconnected;
};

} // namespace SpiritPet

#endif // MOCKCONNECTOR_H
