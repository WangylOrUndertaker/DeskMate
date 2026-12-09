#ifndef IPCCLIENT_H
#define IPCCLIENT_H

#include <QObject>
#include <QLocalSocket>
#include <QJsonArray>
#include <QTimer>

namespace LingChong {

// WorkBuddy 主程序 IPC 客户端（预留通道，当前协议未定，仅实现骨架）。
// 通道优先级（测试指南“数据同步”C1/C2）：IPC（未就绪）> 进度文件（当前主通道）> 数据库快照（兜底）。
class IpcClient : public QObject
{
    Q_OBJECT
public:
    explicit IpcClient(QObject *parent = nullptr);

    void setServerName(const QString &name);
    void start();
    void stop();

    bool isConnected() const { return m_connected; }

signals:
    void tasksReceived(const QJsonArray &tasks);
    void connectionChanged(bool connected);

private slots:
    void tryConnect();
    void onConnected();
    void onDisconnected();
    void onReadyRead();

private:
    QString m_serverName;
    QLocalSocket m_socket;
    QTimer m_reconnectTimer;
    bool m_connected = false;
};

} // namespace LingChong

#endif // IPCCLIENT_H
