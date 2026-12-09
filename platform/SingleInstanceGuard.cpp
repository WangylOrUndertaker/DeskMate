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

QString SingleInstanceGuard::serverNameStatic()
{
    return QString::fromLatin1(kServerName);
}

QString SingleInstanceGuard::serverName() const
{
    return serverNameStatic();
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
        socket.write("activate\n");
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

    // 按行解析命令：每读到一行就转发给命令处理方；由处理方决定是否写回响应。
    // 协议简单（测试工具用），不做分帧校验：一行 = 一条命令。
    connect(client, &QLocalSocket::readyRead, this, [this, client]() {
        while (client->canReadLine()) {
            const QByteArray line = client->readLine().trimmed();
            if (line.isEmpty())
                continue;
            emit commandReceived(QString::fromUtf8(line), client);
        }
    });
}

} // namespace SpiritPet
