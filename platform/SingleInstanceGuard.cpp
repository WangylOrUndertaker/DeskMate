#include "SingleInstanceGuard.h"

#include <QLocalSocket>

namespace DeskMate {

// 单实例管道名（与产品名一致）。
//
// T-287 改名：这里**故意保留旧名 "SpiritPet-pet3d" 作为第二个探测目标**。
// 原因是常识性的升级场景：用户开着旧版（进程仍在托盘里），装完新版再启动 →
// 若只认新管道名，新实例探测不到旧实例 → 两个进程同时活着 → 两份托盘图标、
// 两份待办调度、同一份 settings.json 被两个进程争抢写入（后写的覆盖先写的）。
// 因此 tryLock() 会先试新名、再试旧名，任一能连上就退出本实例。
static constexpr const char *kServerName = "DeskMate-app";
static constexpr const char *kLegacyServerName = "SpiritPet-pet3d";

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
    // ⚠ 这里绝对不能用 QLocalServer::removeServer() 来"清理残留管道"。
    //
    // 实测结论（2026-12-10，T-220）：
    //   · Qt 5.15 在 Windows 上的 removeServer() 是**空实现**（qlocalserver_win.cpp:236
    //     直接 return true），完全不清管道；
    //   · 而 addListener() 创建命名管道时用的是 **PIPE_UNLIMITED_INSTANCES**，
    //     同名管道的多个实例可以同时存在。
    // 所以"先 removeServer 再 listen"从来不会失败——第二个实例照样能 listen 成功，
    // 单实例机制形同虚设。旧代码写 removeServer() 是照着 Unix 语义抄的，在 Windows 上无效。
    //
    // 正确做法：用"能否连上既有管道"来判断是否已有实例在运行。
    //   ① 能连上 → 旧实例活着 → 发激活消息，返回 false（本实例退出）；
    //   ② 连不上 → 没有活实例（管道不存在，或上次崩溃留下孤儿管道）→ 直接 listen。
    // 注意不要在"连不上"时调用 removeServer：它本来就不做事，写了反而误导后来者。
    // 先探测新名，再探测旧名（T-287 升级过渡：旧版可能正开着）。
    for (const char *probeName : {kServerName, kLegacyServerName}) {
        QLocalSocket probe;
        probe.connectToServer(QString::fromLatin1(probeName));
        if (probe.waitForConnected(500)) {
            // 已有实例在运行：发激活消息，让旧实例把窗口提到前面
            probe.write("activate\n");
            probe.flush();
            probe.waitForBytesWritten(500);
            probe.disconnectFromServer();
            return false;
        }
        probe.abort();
    }

    if (m_server.listen(serverName()))
        return true;    // 本实例为首个实例

    // listen 失败通常是权限问题（极少数是管道名被占），上报原因便于排查
    qWarning() << "[DeskMate] 单实例管道监听失败：" << m_server.errorString();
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

} // namespace DeskMate
