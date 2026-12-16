#ifndef COMMANDCHANNEL_H
#define COMMANDCHANNEL_H

#include <QObject>
#include <QJsonObject>
#include <QString>

class QLocalSocket;

namespace DeskMate {

class AppCore;

// 本地命令通道（E2E 测试支撑 / 排障）。T-937 从 AppCore 抽离（架构 P1-2）。
// 命令协议是测试/排障基建，独立成类后其变更不震动内核生命周期与装配。
// 是 AppCore 的友元：直接访问其扩展指针，保持原分发逻辑不变。
class CommandChannel : public QObject
{
    Q_OBJECT
public:
    explicit CommandChannel(AppCore *core, QObject *parent = nullptr);

    // 处理一行命令；需要响应时向 client 写一行 JSON。
    void handleCommand(const QString &line, QLocalSocket *client);

private:
    AppCore *m_core = nullptr;
};

} // namespace DeskMate

#endif // COMMANDCHANNEL_H
