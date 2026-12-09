#include "SingleInstanceGuard.h"

#include <QLocalSocket>

namespace SpiritPet {

// 单实例管道名（与仓库名一致；改名后旧实例若仍在运行会使用旧管道名，视为不同实例）
static constexpr const char *kServerName = "SpiritPet-pet3d";

SingleInstanceGuard::SingleInstanceGuard(QObject *parent)
    : QObject(parent)
{
    connect(&m_server, &QLocalServer::newConnection,
            this, &SingleInstanceGuard::onNewConnection);
}

QString SingleInstanceGuard::serverName() const
{
    return QString::fromLatin1(kServerName);
}

bool SingleInstanceGuard::tryLock()
{
    // 若旧实例已退出但管道残留（上次崩溃），先移除再监听
    QLocalServer::removeServer(serverName());

    if (m_server.listen(serverName())) {
        return true;    // 本实例为首个实例
    }

    // 已有实例在运行：发送激活消息后退出
    QLocalSocket socket;
    socket.connectToServer(serverName());
    if (socket.waitForConnected(500)) {
        socket.write("activate");
        socket.flush();
        socket.waitForBytesWritten(500);
    }
    return false;
}

void SingleInstanceGuard::onNewConnection()
{
    QLocalSocket *client = m_server.nextPendingConnection();
    if (!client)
        return;

    // 连接后由事件循环读取内容；断开时自动销毁
    connect(client, &QLocalSocket::disconnected, client, &QLocalSocket::deleteLater);

    // 当前协议仅“激活”一种消息：收到任何数据都视为激活请求
    connect(client, &QLocalSocket::readyRead, this, [this, client]() {
        client->readAll();
        emit activationRequested();
    });
}

} // namespace SpiritPet
