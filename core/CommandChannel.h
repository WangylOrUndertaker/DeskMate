#ifndef COMMANDCHANNEL_H
#define COMMANDCHANNEL_H

#include <QObject>
#include <QJsonObject>
#include <QString>
#include <QHash>
#include <QSet>
#include <functional>

class QLocalSocket;

namespace DeskMate {

class AppCore;

// 本地命令通道（E2E 测试支撑 / 排障）。T-937 从 AppCore 抽离（架构 P1-2）。
// T-1011：注册表化——handleCommand 只做 解析→鉴权→查表分发→回执，
// 每条命令一个 handler（CommandSpec），新增命令零改分发核心；
// readonly 分类 + 生产写命令需握手 token（selftest 启动信任）。
class CommandChannel : public QObject
{
    Q_OBJECT
public:
    explicit CommandChannel(AppCore *core, QObject *parent = nullptr);

    // 处理一行命令；需要响应时向 client 写一行 JSON。
    void handleCommand(const QString &line, QLocalSocket *client);

    // T-1011：selftest 启动信任模式（写命令免 token）；生产默认 false。
    void setTrusted(bool trusted) { m_trusted = trusted; }

    // 命令注册表快照（供协议表对账/诊断）：name → readonly。
    QHash<QString, bool> commandSpecs() const;

private:
    void dispatch(const QString &cmd, const QString &arg, QLocalSocket *client);
    void registerCommands();
    bool authorized(const QString &cmd, const QString &arg, QLocalSocket *client);
    QString readToken() const;

    struct CommandSpec {
        bool readonly = false;
        std::function<void(const QString &, QLocalSocket *)> handler;
    };
    QHash<QString, CommandSpec> m_specs;
    QSet<QLocalSocket *> m_authed;   // 已握手连接（断开自动移除）
    AppCore *m_core = nullptr;
    bool m_trusted = false;
};

} // namespace DeskMate

#endif // COMMANDCHANNEL_H
